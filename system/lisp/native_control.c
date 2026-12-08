/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "transfer.h"

enum ControlPhase { CONTROL_START, CONTROL_BLOCK, CONTROL_CATCH, CONTROL_PROTECTED,
                    CONTROL_CLEANUP, CONTROL_TAG_START, CONTROL_TAG_SEGMENT };

static bool argument(LispWorld *world, LispValue *list, LispValue *value)
{
    if (lisp_take(world, list, value)) {
        return true;
    }
    lisp_error(world, "program-error: missing control operand");
    return false;
}

static void return_saved(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    lisp_return_values(world, process, frame->slots[3], frame->slots[4]);
}

LispValue lisp_control_token(LispWorld *world)
{
    LispValue value = lisp_alloc(world, LISP_VECTOR, 1);
    LispValue *fields = lisp_object(world, value, LISP_VECTOR);
    if (fields != NULL) {
        fields[0] = 0;
    }
    return value;
}

static void start_scope(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue name = frame->slots[0], args = frame->slots[1];
    LispValue first, second;
    if (!argument(world, &args, &first)) {
        return;
    }
    LispValue arguments = LISP_NIL;
    if (lisp_named(world, name, "%CONTROL-BLOCK") || lisp_named(world, name, "%CONTROL-TAGBODY")) {
        LispValue key = lisp_control_token(world);
        if (world->error != NULL) {
            return;
        }
        lisp_store(world, &frame->slots[2], key);
        arguments = lisp_cons(world, key, LISP_NIL);
        frame->phase = lisp_named(world, name, "%CONTROL-BLOCK") ? CONTROL_BLOCK : CONTROL_TAG_START;
    } else if (lisp_named(world, name, "%CONTROL-CATCH")) {
        lisp_store(world, &frame->slots[2], first);
        if (!argument(world, &args, &first)) {
            return;
        }
        frame->phase = CONTROL_CATCH;
    } else {
        if (!argument(world, &args, &second)) {
            return;
        }
        lisp_mark_cleanup_function(world, frame, second);
        lisp_store(world, &frame->slots[2], second);
        frame->phase = CONTROL_PROTECTED;
    }
    if (args != LISP_NIL) {
        lisp_error(world, "program-error: extra control operands");
        return;
    }
    if (world->error == NULL) {
        lisp_push_apply(world, process, first, arguments);
    }
}

static LispFrame *destination(LispWorld *world, LispFrame *frame, LispValue kind, LispValue key)
{
    for (LispFrame *target = frame->caller; target != NULL; target = target->caller) {
        if (target->kind == FRAME_NATIVE && target->scope == key &&
            target->scope != LISP_NIL && lisp_named(world, kind, "%CONTROL-RETURN")) {
            return target;
        }
        if (target->kind != FRAME_APPLY) {
            continue;
        }
        if (target->phase == CONTROL_BLOCK && lisp_named(world, target->slots[0], "%CONTROL-BLOCK") &&
            lisp_named(world, kind, "%CONTROL-RETURN") &&
            target->slots[2] == key) {
            return target;
        }
        if (target->phase == CONTROL_CATCH && lisp_named(world, target->slots[0], "%CONTROL-CATCH") &&
            lisp_named(world, kind, "%CONTROL-THROW") &&
            lisp_eql(world, target->slots[2], key)) {
            return target;
        }
        if (target->phase == CONTROL_TAG_SEGMENT && lisp_named(world, target->slots[0], "%CONTROL-TAGBODY") &&
            lisp_named(world, kind, "%CONTROL-GO") &&
            target->slots[2] == key) {
            return target;
        }
    }
    lisp_error(world, "control-error: no active target");
    return NULL;
}

static void transfer(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue name = frame->slots[0], args = frame->slots[1];
    LispValue key, values;
    if (!argument(world, &args, &key) || !argument(world, &args, &values)) {
        return;
    }
    bool go = lisp_named(world, name, "%CONTROL-GO");
    uint32_t count;
    if (args != LISP_NIL || (!go && !lisp_list_length(world, values, &count)) ||
        (go && ((values & 3u) != 0 || lisp_number(values) < 0))) {
        lisp_error(world, "program-error: invalid control transfer arguments");
        return;
    }
    LispFrame *target = destination(world, frame, name, key);
    if (target != NULL) {
        LispValue first = go ? values : LISP_NIL, rest = values;
        if (!go) {
            lisp_take(world, &rest, &first);
        }
        lisp_begin_transfer(world, process, target, go ? LISP_TRANSFER_GO : LISP_TRANSFER_RETURN,
                            first, go ? LISP_UNBOUND : values);
    }
}

static void tag_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->phase == CONTROL_TAG_START) {
        lisp_store(world, &frame->slots[3], frame->value);
        frame->phase = CONTROL_TAG_SEGMENT;
        frame->limit = 0;
    } else if (frame->transfer_mode == LISP_TRANSFER_GO) {
        frame->limit = (uint32_t)lisp_number(frame->value);
        frame->transfer_mode = 0;
    }
    const LispValue *vector = lisp_object(world, frame->slots[3], LISP_VECTOR);
    if (vector == NULL) {
        lisp_error(world, "program-error: missing TAGBODY segments");
    } else if (frame->limit >= vector[0]) {
        lisp_return_frame(world, process, LISP_NIL);
    } else {
        lisp_push_apply(world, process, vector[1u + frame->limit++], LISP_NIL);
    }
}

static void special_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->phase == 0) {
        LispValue args = frame->slots[1], name, always, init;
        if (!argument(world, &args, &name) || !argument(world, &args, &always) ||
            !argument(world, &args, &init) || !lisp_bindable(world, name) || args != LISP_NIL) {
            lisp_error(world, "program-error: malformed native special declaration");
            return;
        }
        lisp_store(world, &frame->slots[2], name);
        if (init != LISP_NIL && (always != LISP_NIL || lisp_special_unbound(world, name))) {
            frame->phase = 1;
            lisp_push_apply(world, process, init, LISP_NIL);
            return;
        }
    }
    LispValue name = frame->slots[2];
    lisp_proclaim_special(world, name, frame->value, frame->phase != 0);
    lisp_return_frame(world, process, name);
}

static void list_length_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->phase == 0) {
        LispValue args = frame->slots[1], list;
        if (!argument(world, &args, &list) || args != LISP_NIL) {
            lisp_error(world, "program-error: DOLIST scanner requires one argument");
            return;
        }
        lisp_start_list_scan(world, frame, list);
        frame->phase = 1;
    }
    if (lisp_list_scan_step(world, frame, "type-error: DOLIST requires a proper list")) {
        lisp_return_frame(world, process, lisp_fixnum((int32_t)frame->limit));
    }
}

bool lisp_control_named(LispWorld *world, LispValue name)
{
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    const LispValue *text = symbol == NULL ? NULL :
        lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    if (text == NULL || text[0] < 10u || text[1] != '%' || text[9] != '-') {
        return false;
    }
    static const char *names[] = {"%CONTROL-BLOCK", "%CONTROL-CATCH", "%CONTROL-PROTECT",
                                  "%CONTROL-TAGBODY", "%CONTROL-RETURN", "%CONTROL-THROW",
                                  "%CONTROL-GO", "%CONTROL-SPECIAL", "%CONTROL-DOLIST-LENGTH"};
    for (uint32_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (lisp_named(world, name, names[i])) {
            return true;
        }
    }
    return false;
}

void lisp_control_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue name = frame->slots[0];
    if (lisp_named(world, name, "%CONTROL-DOLIST-LENGTH")) {
        list_length_step(world, process, frame);
        return;
    }
    if (lisp_named(world, name, "%CONTROL-SPECIAL")) {
        special_step(world, process, frame);
        return;
    }
    if (lisp_named(world, name, "%CONTROL-RETURN") || lisp_named(world, name, "%CONTROL-THROW") ||
        lisp_named(world, name, "%CONTROL-GO")) {
        transfer(world, process, frame);
        return;
    }
    switch (frame->phase) {
    case CONTROL_START:
        start_scope(world, process, frame);
        break;
    case CONTROL_TAG_START:
    case CONTROL_TAG_SEGMENT:
        tag_step(world, process, frame);
        break;
    case CONTROL_PROTECTED:
        lisp_store(world, &frame->slots[3], frame->value);
        lisp_store(world, &frame->slots[4], frame->values);
        lisp_clear_cleanup(world, frame);
        frame->phase = CONTROL_CLEANUP;
        lisp_push_apply(world, process, frame->slots[2], LISP_NIL);
        break;
    case CONTROL_CLEANUP:
        return_saved(world, process, frame);
        break;
    default:
        lisp_return_values(world, process, frame->value, frame->values);
        break;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
