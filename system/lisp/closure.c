/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

LispValue lisp_lambda(LispWorld *world, LispValue forms, LispValue environment)
{
    LispValue params;
    uint32_t count;
    if (!lisp_take(world, &forms, &params) || !lisp_parameters_valid(world, params) ||
        !lisp_list_length(world, forms, &count)) {
        return lisp_error(world, "program-error: malformed lambda list or body");
    }
    uint32_t mark = lisp_root_mark(world);
    LispValue roots[2] = {LISP_NIL, LISP_NIL};
    if (!lisp_root_push(world, roots, 2)) {
        return LISP_NIL;
    }
    LispValue result = LISP_NIL;
    if (lisp_special_declarations(world, &forms, &roots[1]) && lisp_reserve(world, 0, 12)) {
        lisp_store(world, &roots[0], lisp_alloc(world, LISP_INTERPRETED_BODY, 3));
        LispValue *body = lisp_object(world, roots[0], LISP_INTERPRETED_BODY);
        if (body != NULL) {
            lisp_store(world, &body[0], params);
            lisp_store(world, &body[1], forms);
            lisp_store(world, &body[2], roots[1]);
            result = lisp_alloc(world, LISP_CLOSURE, 3);
            LispValue *closure = lisp_object(world, result, LISP_CLOSURE);
            if (closure != NULL) {
                lisp_store(world, &closure[0], roots[0]);
                closure[1] = 1;
                lisp_store(world, &closure[2], environment);
            }
        }
    }
    lisp_root_restore(world, mark);
    return result;
}

LispValue lisp_function(LispWorld *world, LispValue name)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    if (symbol == NULL) {
        return lisp_error(world, "program-error: expected a function name");
    }
    if (symbol[LISP_SYM_FUNCTION] != LISP_UNBOUND) {
        return symbol[LISP_SYM_FUNCTION];
    }
    if (!lisp_builtin_named(world, name)) {
        return lisp_error(world, "undefined-function");
    }
    LispValue value = lisp_alloc(world, LISP_BUILTIN, 1);
    LispValue *builtin = lisp_object(world, value, LISP_BUILTIN);
    if (builtin != NULL) {
        lisp_store(world, &builtin[0], name);
    }
    return value;
}

void lisp_publish_function(LispWorld *world, LispValue name, LispValue function, bool macro)
{
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    lisp_store(world, &symbol[macro ? LISP_SYM_MACRO : LISP_SYM_FUNCTION], function);
    symbol[macro ? LISP_SYM_FUNCTION : LISP_SYM_MACRO] = LISP_UNBOUND;
    if (world->definition_published != NULL) {
        world->definition_published(world, name);
    }
}

LispValue lisp_define(LispWorld *world, LispValue forms, LispValue environment, bool macro)
{
    if (!world->loading_seed) {
        return lisp_error(world, "program-error: interpreted definitions require a seed load");
    }
    LispValue name;
    if (!lisp_take(world, &forms, &name) || !lisp_bindable(world, name)) {
        return lisp_error(world, "program-error: expected a definition name");
    }
    LispValue closure = lisp_lambda(world, forms, environment);
    if (world->error != NULL) {
        return LISP_NIL;
    }
    lisp_publish_function(world, name, closure, macro);
    return name;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
