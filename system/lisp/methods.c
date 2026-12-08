/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "structures.h"

static const LispValue *method_body(LispWorld *world, LispValue value)
{
    const LispValue *closure = lisp_object(world, value, LISP_CLOSURE);
    return closure == NULL ? NULL : lisp_object(world, closure[0], LISP_METHOD_BODY);
}

LispValue lisp_method_resolve(LispWorld *world, LispValue closure, LispValue arguments)
{
    const LispValue *body = method_body(world, closure);
    if (body == NULL) {
        return closure;
    }
    LispValue first;
    if (!lisp_take(world, &arguments, &first)) {
        return lisp_error(world, "program-error: method requires a first argument");
    }
    const LispValue *instance = lisp_object(world, first, LISP_STRUCT);
    LispValue descriptor = instance == NULL ? LISP_NIL : instance[LISP_STRUCT_TAG];
    LispValue methods = body[0], fallback = LISP_NIL, entry;
    while (lisp_take(world, &methods, &entry)) {
        const LispValue *binding = lisp_pair(world, entry);
        if (binding[0] == descriptor) {
            return binding[1];
        }
        if (binding[0] == LISP_NIL) {
            fallback = binding[1];
        }
    }
    return fallback == LISP_NIL ? lisp_error(world, "missing-method") : fallback;
}

static LispValue replace(LispWorld *world, LispValue old, LispValue descriptor, LispValue closure)
{
    LispValue result = lisp_cons(world, lisp_cons(world, descriptor, closure), LISP_NIL);
    if (world->error != NULL) {
        return LISP_NIL;
    }
    LispValue *tail = lisp_pair(world, result) + 1u;
    LispValue entry;
    while (lisp_take(world, &old, &entry)) {
        const LispValue *binding = lisp_pair(world, entry);
        if (binding[0] != descriptor) {
            lisp_store(world, tail, lisp_cons(world, entry, LISP_NIL));
            if (world->error != NULL) {
                return LISP_NIL;
            }
            tail = lisp_pair(world, *tail) + 1u;
        }
    }
    return result;
}

LispValue lisp_method_publish(LispWorld *world, const char *ignored, LispValue args)
{
    (void)ignored;
    LispValue name, type, implementation;
    if (!lisp_take(world, &args, &name) || !lisp_bindable(world, name) ||
        !lisp_take(world, &args, &type) || !lisp_take(world, &args, &implementation) ||
        args != LISP_NIL || lisp_object(world, implementation, LISP_CLOSURE) == NULL) {
        return lisp_error(world, "program-error: malformed method definition");
    }
    LispValue descriptor = lisp_struct_descriptor(world, type);
    if (type != LISP_NIL && descriptor == LISP_NIL) {
        return lisp_error(world, "type-error: unknown method struct type");
    }
    LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    const LispValue *old = method_body(world, symbol[LISP_SYM_FUNCTION]);
    LispValue methods = old == NULL ? LISP_NIL : old[0];
    uint32_t count;
    if (!lisp_list_length(world, methods, &count) || !lisp_reserve(world, count + 2u, 8)) {
        return LISP_NIL;
    }
    methods = replace(world, methods, descriptor, implementation);
    if (world->error != NULL) {
        return LISP_NIL;
    }
    LispValue body_value = lisp_alloc(world, LISP_METHOD_BODY, 1);
    LispValue *body = lisp_object(world, body_value, LISP_METHOD_BODY);
    if (body == NULL) {
        return LISP_NIL;
    }
    lisp_store(world, &body[0], methods);
    LispValue value = lisp_alloc(world, LISP_CLOSURE, 2);
    LispValue *closure = lisp_object(world, value, LISP_CLOSURE);
    if (closure != NULL) {
        lisp_store(world, &closure[0], body_value);
        closure[1] = 0;
        lisp_publish_function(world, name, value, false);
    }
    return name;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
