/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "arguments.h"

bool lisp_expand_parameter(LispWorld *world, LispValue form, LispParameterMode mode,
                             LispParameter *parameter)
{
    parameter->name = form;
    parameter->init = LISP_NIL;
    parameter->supplied = LISP_NIL;
    if ((mode == OPTIONAL || mode == KEY) && lisp_take(world, &form, &parameter->name) &&
        form != LISP_NIL) {
        if (!lisp_take(world, &form, &parameter->init) ||
            (form != LISP_NIL &&
             (!lisp_take(world, &form, &parameter->supplied) ||
              !lisp_bindable(world, parameter->supplied))) || form != LISP_NIL) {
            return false;
        }
    }
    return lisp_bindable(world, parameter->name) &&
           (parameter->supplied == LISP_NIL || lisp_bindable(world, parameter->supplied));
}

bool lisp_parameter_marker(LispWorld *world, LispValue form, LispParameterMode *mode, bool *recognized)
{
    *recognized = true;
    if (lisp_named(world, form, "&OPTIONAL")) {
        if (*mode != REQUIRED) {
            return false;
        }
        *mode = OPTIONAL;
    } else if (lisp_named(world, form, "&REST") || lisp_named(world, form, "&BODY")) {
        if (*mode > OPTIONAL) {
            return false;
        }
        *mode = REST;
    } else if (lisp_named(world, form, "&KEY")) {
        if (*mode == REST || *mode == KEY) {
            return false;
        }
        *mode = KEY;
    } else {
        *recognized = false;
    }
    return true;
}

static bool register_parameter(LispWorld *world, LispValue name, LispValue *seen, uint32_t *count)
{
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    const LispValue *string = lisp_object(world, symbol[LISP_SYM_NAME], LISP_STRING);
    if ((string[0] != 0 && string[1] == '&') || *count == 64u) {
        return false;
    }
    for (uint32_t i = 0; i < *count; i++) {
        if (seen[i] == name) {
            return false;
        }
    }
    seen[(*count)++] = name;
    return true;
}

bool lisp_parameters_valid(LispWorld *world, LispValue params)
{
    uint32_t count;
    if (!lisp_list_length(world, params, &count)) {
        return false;
    }
    LispValue seen[64];
    uint32_t used = 0;
    LispParameterMode mode = REQUIRED;
    LispValue form;
    while (lisp_take(world, &params, &form)) {
        bool recognized = false;
        if (!lisp_parameter_marker(world, form, &mode, &recognized)) {
            return false;
        }
        if (recognized) {
            continue;
        }
        LispParameter parameter;
        if (mode == AFTER_REST || !lisp_expand_parameter(world, form, mode, &parameter) ||
            !register_parameter(world, parameter.name, seen, &used) ||
            (parameter.supplied != LISP_NIL &&
             !register_parameter(world, parameter.supplied, seen, &used))) {
            return false;
        }
        if (mode == REST) {
            mode = AFTER_REST;
        }
    }
    return mode != REST;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
