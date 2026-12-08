/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "execution.h"
#include "module.h"

#include <stdlib.h>

static LispValue definition_symbol(LispWorld *world, LispValue form)
{
    LispValue op, name;
    if (!lisp_take(world, &form, &op) || !lisp_take(world, &form, &name) ||
        (!lisp_named(world, op, "%LAMBDA-DEF") && !lisp_bindable(world, name))) {
        return lisp_error(world, "program-error: expected a definition name");
    }
    return name;
}

static void compile_definition(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    LispValue form = frame->slots[0];
    LispValue name = definition_symbol(world, form);
    LispValue compiler = lisp_intern(world, "%CC-COMPILE", 11);
    const LispValue *binding = lisp_object(world, compiler, LISP_SYMBOL);
    if (world->error != NULL) {
        return;
    }
    if (binding == NULL || binding[LISP_SYM_FUNCTION] == LISP_UNBOUND) {
        lisp_error(world, "program-error: load the Lisp compiler before defining functions");
        return;
    }
    if (!lisp_reserve(world, 2, 0)) {
        return;
    }
    LispValue forms = lisp_cons(world, form, LISP_NIL);
    LispValue arguments = lisp_cons(world, forms, LISP_NIL);
    frame->phase = 1;
    lisp_store(world, &frame->slots[2], name);
    lisp_push_apply(world, process, compiler, arguments);
}

void lisp_native_define_step(LispWorld *world, LispProcess *process, LispFrame *frame)
{
    if (frame->phase == 0) {
        compile_definition(world, process, frame);
        return;
    }
    if (frame->phase == 2) {
        lisp_return_values(world, process, frame->value, frame->values);
        return;
    }
    ModuleBuffer output = {0};
    if (!module_encode(world, frame->value, &output)) {
        free(output.bytes);
        lisp_error(world, "program-error: bad or oversized native compiler output");
        return;
    }
    LispModule *module = lisp_module_install(world, &output);
    free(output.bytes);
    if (module != NULL) {
        LispValue result = frame->slots[2];
        if (result == LISP_NIL) {
            result = module->anonymous;
            LispValue *closure = lisp_object(world, result, LISP_CLOSURE);
            if (closure != NULL && closure[1] == 1u) {
                lisp_store(world, &closure[2], frame->slots[1]);
            }
            module->anonymous = LISP_NIL;
        }
        if (frame->mode != 0) {
            frame->phase = 2;
            lisp_store(world, &frame->slots[2], result);
            lisp_push_apply(world, process, result, LISP_NIL);
        } else {
            lisp_return_frame(world, process, result);
        }
    }
}

LispValue lisp_publish_native(LispWorld *world, const char *name, LispValue args)
{
    LispValue symbol, function;
    if (!lisp_take(world, &args, &symbol) || !lisp_bindable(world, symbol) ||
        !lisp_take(world, &args, &function) || lisp_native_descriptor(world, function) == NULL ||
        args != LISP_NIL) {
        return lisp_error(world, "program-error: expected a name and native definition");
    }
    lisp_publish_function(world, symbol, function, name[9] == 'M');
    return symbol;
}

bool lisp_native_definitions(LispWorld *world)
{
    LispValue compiler = lisp_intern(world, "%CC-COMPILE", 11);
    const LispValue *symbol = lisp_object(world, compiler, LISP_SYMBOL);
    return symbol != NULL && symbol[LISP_SYM_FUNCTION] != LISP_UNBOUND;
}

void lisp_native_lambda(LispWorld *world, LispFrame *frame, LispValue operands)
{
    LispValue marker = lisp_intern(world, "%LAMBDA-DEF", 11);
    if (world->error != NULL || !lisp_reserve(world, 2, 0)) {
        return;
    }
    LispValue form = lisp_cons(world, marker, lisp_cons(world, LISP_NIL, operands));
    if (world->error == NULL) {
        lisp_frame_begin(world, frame, FRAME_DEFINE, form, frame->slots[1]);
    }
}

void lisp_native_form(LispWorld *world, LispFrame *frame, LispValue form)
{
    if (!lisp_reserve(world, 2, 0)) {
        return;
    }
    LispValue operands = lisp_cons(world, LISP_NIL, lisp_cons(world, form, LISP_NIL));
    if (world->error == NULL) {
        lisp_native_lambda(world, frame, operands);
        frame->mode = 1;
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
