/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "primitive_slots.h"
#include "module.h"
#include "structures.h"
#include "transfer.h"
#include "condition.h"
#include "console_read.h"
#include "device_bridge.h"

enum CallPhase {
    CALL_BEGIN, CALL_SCAN, CALL_OPERATOR, CALL_ARGUMENT, CALL_SLOT_ARGUMENT, CALL_MACRO, CALL_EXPANDED
};
enum ApplyMode { APPLY_NAMED, APPLY_BUILTIN, APPLY_RETURN, APPLY_SLOTS };

/* Slots 0..2 hold the forms, environment and operator. List validation owns 6..7. */
enum { FIRST_VALUE = 3, VALUE_CAPACITY = 3 };

LispFrame *lisp_push_apply(LispWorld *world, LispProcess *process, LispValue fn, LispValue args)
{
    return lisp_push_form(world, process, FRAME_APPLY, fn, args);
}

static void call_argument(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    LispValue next;
    if (!lisp_next_form(world, frame, &next, "program-error: argument list changed")) {
        if (world->error != NULL) {
            return;
        }
        if (frame->mode == APPLY_SLOTS) {
            frame->kind = FRAME_APPLY;
            frame->phase = 0;
            frame->first_argument = FIRST_VALUE;
            frame->argument_count = frame->limit;
            lisp_store(world, &slots[0], slots[2]);
            slots[1] = LISP_NIL;
            slots[2] = LISP_NIL;
            frame->values = LISP_UNBOUND;
            frame->values_slot = LISP_NO_SLOT;
        } else {
            lisp_frame_begin(world, frame, FRAME_APPLY, slots[2], slots[3]);
        }
        return;
    }
    frame->phase = frame->mode == APPLY_SLOTS ? CALL_SLOT_ARGUMENT : CALL_ARGUMENT;
    lisp_push_eval(world, process, next, slots[1]);
}

static void begin_call(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    const LispValue *symbol = lisp_object(world, slots[2], LISP_SYMBOL);
    if (symbol != NULL && symbol[LISP_SYM_MACRO] != LISP_UNBOUND) {
        frame->phase = CALL_MACRO;
        lisp_push_apply(world, process, symbol[LISP_SYM_MACRO], slots[0]);
    } else if (lisp_pair(world, slots[2]) != NULL) {
        frame->phase = CALL_OPERATOR;
        lisp_push_eval(world, process, slots[2], slots[1]);
    } else {
        if (symbol != NULL && symbol[LISP_SYM_FUNCTION] == LISP_UNBOUND && frame->limit > 0 &&
            frame->limit <= VALUE_CAPACITY && lisp_cached_primitive(symbol) != FAST_NONE) {
            frame->mode = APPLY_SLOTS;
        }
        call_argument(world, process, frame);
    }
}

static void routine_call(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    switch (frame->phase) {
    case CALL_BEGIN:
        lisp_start_list_scan(world, frame, slots[0]);
        frame->phase = CALL_SCAN;
        return;
    case CALL_SCAN:
        if (lisp_list_scan_step(world, frame, "program-error: expected an argument list")) {
            begin_call(world, process, frame);
        }
        return;
    case CALL_OPERATOR:
        lisp_store(world, &slots[2], frame->value);
        break;
    case CALL_SLOT_ARGUMENT:
        lisp_store(world, &slots[FIRST_VALUE + frame->index - 1], frame->value);
        break;
    case CALL_ARGUMENT: {
        LispValue cell = lisp_cons(world, frame->value, LISP_NIL);
        if (world->error != NULL) {
            return;
        }
        if (slots[3] == LISP_NIL) {
            lisp_store(world, &slots[3], cell);
        } else {
            lisp_store(world, &lisp_pair(world, slots[4])[1], cell);
        }
        lisp_store(world, &slots[4], cell);
        break;
    }
    case CALL_MACRO:
        frame->phase = CALL_EXPANDED;
        lisp_push_eval(world, process, frame->value, slots[1]);
        return;
    default:
        lisp_return_values(world, process, frame->value, frame->values);
        return;
    }
    call_argument(world, process, frame);
}

static void expand_macro(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->phase != 0) {
        lisp_store(world, &slots[0], frame->value);
        if (frame->mode != 0) {
            LispValue result = lisp_two_values(world, slots[0], LISP_TRUE);
            lisp_return_values(world, process, result, frame->values);
            return;
        }
    }
    const LispValue *pair = lisp_pair(world, slots[0]);
    const LispValue *symbol = pair == NULL ? NULL : lisp_object(world, pair[0], LISP_SYMBOL);
    if (symbol == NULL || symbol[LISP_SYM_MACRO] == LISP_UNBOUND) {
        LispValue intrinsic = symbol == NULL ? LISP_NIL : lisp_intrinsic_macro(world, pair[0]);
        if (intrinsic != LISP_NIL) {
            if (frame->index++ >= LISP_DEPTH) {
                lisp_error(world, "storage-condition: macro expansion nesting limit");
                return;
            }
            lisp_store(world, &frame->value, lisp_cons(world, intrinsic, pair[1]));
            frame->phase = 1;
            return;
        }
        LispValue flag = frame->phase == 0 ? LISP_NIL : LISP_TRUE;
        LispValue result = lisp_two_values(world, slots[0], flag);
        lisp_return_values(world, process, result, frame->values);
    } else if (frame->index++ >= LISP_DEPTH) {
        lisp_error(world, "storage-condition: macro expansion nesting limit");
    } else {
        frame->phase = 1;
        lisp_push_apply(world, process, symbol[LISP_SYM_MACRO], pair[1]);
    }
}

static bool indirect_call(LispWorld *world, LispFrame *frame)
{
    if (frame->index++ >= LISP_DEPTH) {
        lisp_error(world, "storage-condition: indirect call nesting limit");
        return false;
    }
    frame->mode = 0;
    return true;
}

static void apply_primitive(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (lisp_apply_builtin(world, process, frame)) {
        return;
    }
    LispValue name = slots[0];
    if (lisp_named(world, name, "FUNCALL")) {
        if (!indirect_call(world, frame)) {
            return;
        }
        if (!lisp_take(world, &slots[1], &slots[0])) {
            lisp_error(world, "program-error: FUNCALL requires a function");
        }
    } else if (lisp_named(world, name, "APPLY")) {
        if (indirect_call(world, frame)) {
            lisp_begin_splice(world, frame);
        }
    } else if (lisp_named(world, name, "MACROEXPAND") ||
               lisp_named(world, name, "MACROEXPAND-1")) {
        LispValue form;
        if (!lisp_take(world, &slots[1], &form) || slots[1] != LISP_NIL) {
            lisp_error(world, "program-error: MACROEXPAND takes one argument");
            return;
        }
        lisp_frame_begin(world, frame, FRAME_MACROEXPAND, form, LISP_NIL);
        frame->mode = lisp_named(world, name, "MACROEXPAND-1");
    } else if (lisp_control_named(world, name)) {
        lisp_control_step(world, process, frame);
    } else if (lisp_is_process_call(world, name)) {
        lisp_process_call(world, process, frame);
    } else if (lisp_named(world, name, "EVAL")) {
        LispValue form;
        if (!lisp_take(world, &slots[1], &form) || slots[1] != LISP_NIL) {
            lisp_error(world, "program-error: EVAL takes one form");
        } else {
            lisp_frame_begin(world, frame, FRAME_EVAL, form, LISP_NIL);
        }
    } else if (lisp_named(world, name, "READ")) {
        lisp_read_primitive(world, process, frame, slots[1]);
#ifdef LISP_DEVICE_BRIDGE
    } else if (lisp_named(world, name, "DEVICE-CALL")) {
        lisp_device_enter(world, process, frame);
#endif
    } else if (!lisp_condition_primitive(world, process, frame, name, slots[1])) {
        frame->values = LISP_UNBOUND;
        lisp_error(world, "undefined-function");
    }
}

static void begin_body(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue resolved = lisp_method_resolve(world, frame->slots[0], frame->slots[1]);
    if (world->error != NULL) {
        return;
    }
    lisp_store(world, &frame->slots[0], resolved);
    if (lisp_module_enter(world, process, frame)) {
        return;
    }
    LispValue function = frame->slots[0];
    LispValue arguments = frame->slots[1];
    const LispValue *closure = lisp_object(world, function, LISP_CLOSURE);
    if (closure == NULL) {
        lisp_error(world, "type-error: expected a function");
        return;
    }
    const LispValue *body = lisp_object(world, closure[0], LISP_INTERPRETED_BODY);
    uint32_t count;
    if (body == NULL || closure[1] != 1 || !lisp_list_length(world, body[0], &count)) {
        lisp_error(world, "program-error: expected an interpreted closure");
        return;
    }
    LispFrame *child = lisp_push_frame(world, process, FRAME_BODY, LISP_INPUT_BASE + count * INPUT_WORDS);
    if (child == NULL) {
        return;
    }
    frame->mode = APPLY_RETURN;
    lisp_store(world, &child->closure, function);
    lisp_store(world, &child->specials, world->specials);
    child->restores_specials = true;
    lisp_store(world, &child->slots[0], body[1]);
    lisp_store(world, &child->slots[1], closure[2]);
    lisp_store(world, &child->scope, body[2]);
    if (child->scope == LISP_NIL ||
        lisp_mark_special_references(world, child->scope, &child->slots[1])) {
        lisp_begin_arguments(world, child, body[0], arguments);
    }
}

static void apply_function(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue *slots = frame->slots;
    if (frame->mode == APPLY_SLOTS && lisp_apply_interpreted_slots(world, process, frame)) {
        return;
    }
    if (frame->mode == APPLY_RETURN) {
        lisp_return_values(world, process, frame->value, frame->values);
        return;
    }
    if (frame->mode == APPLY_NAMED) {
        const LispValue *symbol = lisp_object(world, slots[0], LISP_SYMBOL);
        const LispValue *builtin = lisp_object(world, slots[0], LISP_BUILTIN);
        if (symbol != NULL && symbol[LISP_SYM_FUNCTION] != LISP_UNBOUND) {
            lisp_store(world, &slots[0], symbol[LISP_SYM_FUNCTION]);
            begin_body(world, process, frame);
            return;
        }
        if (builtin != NULL) {
            lisp_store(world, &slots[0], builtin[0]);
            frame->mode = APPLY_BUILTIN;
        } else if (symbol == NULL) {
            begin_body(world, process, frame);
            return;
        }
    }
    apply_primitive(world, process, frame);
}

void lisp_call_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->kind == FRAME_CALL) {
        routine_call(world, process, frame);
    } else if (frame->kind == FRAME_APPLY) {
        apply_function(world, process, frame);
    } else if (frame->kind == FRAME_SPLICE) {
        lisp_splice_step(world, frame);
    } else {
        expand_macro(world, process, frame);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
