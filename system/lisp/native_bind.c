/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "arguments.h"
#include "module.h"
#include "primitive_slots.h"

bool lisp_parameter_slots(LispWorld *world, LispValue params, uint32_t *count)
{
    LispParameterMode mode = REQUIRED;
    LispValue form;
    *count = 0;
    while (lisp_take(world, &params, &form)) {
        bool marker;
        LispParameter parameter;
        if (!lisp_parameter_marker(world, form, &mode, &marker)) {
            return false;
        }
        if (!marker) {
            if (!lisp_expand_parameter(world, form, mode, &parameter)) {
                return false;
            }
            *count += parameter.supplied == LISP_NIL ? 1u : 2u;
            if (mode == REST) {
                mode = AFTER_REST;
            }
        }
    }
    return params == LISP_NIL;
}

static LispFrame *native_frame(LispWorld *world, LispProcess *process, LispValue function,
                               const LispValue *closure, const LispValue *descriptor)
{
    LispModule *module = (LispModule *)descriptor[LISP_CODE_MODULE];
    const LispNativeEntry *entries = (const LispNativeEntry *)(module->entries +
                                                             descriptor[LISP_CODE_FIRST]);
    LispFrame *frame = lisp_push_native(world, process, function, entries, descriptor[LISP_CODE_COUNT],
                                       descriptor[LISP_CODE_SLOTS]);
    if (frame != NULL) {
        for (uint32_t i = 0; i < descriptor[LISP_CODE_CAPTURES]; i++) {
            lisp_native_write_slot(world, frame, i, closure[2u + i]);
        }
        module->native_entries++;
    }
    return frame;
}

bool lisp_native_enter_slots(LispWorld *world, LispProcess *process, LispFrame *caller)
{
    LispValue function = caller->slots[caller->call_function];
    const LispValue *symbol = lisp_object(world, function, LISP_SYMBOL);
    if (symbol != NULL) {
        function = symbol[LISP_SYM_FUNCTION];
        if (function == LISP_UNBOUND) {
            LispValue result;
            if (!lisp_primitive_slots(world, symbol, caller, &result)) {
                return false;
            }
            if (world->error == NULL) {
                lisp_native_write_slot(world, caller, caller->result_slot, result);
                caller->values_slot = caller->result_slot;
                caller->values = LISP_UNBOUND;
            }
            return true;
        }
    }
    const LispValue *closure = lisp_object(world, function, LISP_CLOSURE);
    if (closure == NULL) {
        return false;
    }
    const LispValue *descriptor = lisp_object(world, closure[0], LISP_NATIVE_CODE);
    uint32_t count = caller->argument_count;
    if (descriptor == NULL || descriptor[LISP_CODE_PARAMS] != LISP_UNBOUND ||
        descriptor[LISP_CODE_ARGS] != count) {
        return false;
    }

    LispFrame *child = native_frame(world, process, function, closure, descriptor);
    if (child != NULL) {
        child->return_slot = caller->result_slot;
        const LispValue *arguments = caller->slots + caller->first_argument;
        LispValue *slots = child->slots + descriptor[LISP_CODE_CAPTURES];
        for (uint32_t i = 0; i < count; i++) {
            lisp_store(world, &slots[i], arguments[i]);
        }
    }
    return true;
}

static void plan_call(LispWorld *world, LispProcess *process, LispFrame *caller,
                      LispValue lambda_list)
{
    uint32_t count;
    if (!lisp_list_length(world, lambda_list, &count)) {
        lisp_error(world, "program-error: invalid native lambda list");
        return;
    }
    LispFrame *plan = lisp_push_frame(world, process, FRAME_NATIVE_BIND,
                                      LISP_INPUT_BASE + count * INPUT_WORDS);
    if (plan == NULL) {
        return;
    }
    lisp_store(world, &plan->closure, caller->slots[0]);
    lisp_begin_arguments(world, plan, lambda_list, caller->slots[1]);
    caller->mode = 2;
}

bool lisp_module_enter(LispWorld *world, LispProcess *process, LispFrame *caller)
{
    LispValue function = caller->slots[0];
    const LispValue *closure = lisp_object(world, function, LISP_CLOSURE);
    if (closure == NULL) {
        return false;
    }
    const LispValue *descriptor = lisp_object(world, closure[0], LISP_NATIVE_CODE);
    if (descriptor == NULL) {
        return false;
    }
    if (descriptor[LISP_CODE_PARAMS] != LISP_UNBOUND) {
        plan_call(world, process, caller, descriptor[LISP_CODE_PARAMS]);
        return true;
    }
    uint32_t count = descriptor[LISP_CODE_ARGS];
    LispValue arguments = caller->slots[1];
    uint32_t supplied;
    if (!lisp_list_length(world, arguments, &supplied) || supplied != count) {
        lisp_error(world, "program-error: wrong number of native Lisp arguments");
        return true;
    }
    LispFrame *frame = native_frame(world, process, function, closure, descriptor);
    if (frame != NULL) {
        caller->mode = 2;
        for (uint32_t i = 0; i < count; i++) {
            LispValue value;
            lisp_take(world, &arguments, &value);
            lisp_native_write_slot(world, frame, descriptor[LISP_CODE_CAPTURES] + i, value);
        }
    }
    return true;
}

static void enter_planned(LispWorld *world, LispProcess *process, LispFrame *plan)
{
    const LispValue *closure = lisp_object(world, plan->closure, LISP_CLOSURE);
    const LispValue *descriptor = lisp_object(world, closure[0], LISP_NATIVE_CODE);
    LispFrame *frame = native_frame(world, process, plan->closure, closure, descriptor);
    if (frame == NULL) {
        return;
    }
    uint32_t slot = descriptor[LISP_CODE_CAPTURES];
    for (uint32_t i = LISP_INPUT_BASE; i < plan->limit; i += INPUT_WORDS) {
        const LispValue *input = plan->slots + i;
        LispValue value = input[INPUT_VALUE];
        lisp_native_write_slot(world, frame, slot++, value);
        if (input[INPUT_SUPPLIED] != LISP_NIL) {
            lisp_native_write_slot(world, frame, slot++, value == LISP_UNBOUND ? LISP_NIL : LISP_TRUE);
        }
    }
    plan->phase = BODY_DEFAULT;
}

void lisp_native_bind_step(LispWorld *world, LispProcess *process, LispFrame *plan)
{
    if (plan->phase == BODY_BIND) {
        enter_planned(world, process, plan);
    } else if (plan->phase == BODY_DEFAULT) {
        lisp_return_values(world, process, plan->value, plan->values);
    } else {
        lisp_argument_plan_step(world, plan);
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
