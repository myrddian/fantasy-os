/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "lisp.h"

static bool collect_specials(LispWorld *world, LispValue clauses, LispValue *names)
{
    uint32_t count;
    if (!lisp_list_length(world, clauses, &count)) {
        return false;
    }
    LispValue clause;
    while (lisp_take(world, &clauses, &clause)) {
        LispValue kind, name;
        if (!lisp_take(world, &clause, &kind) || !lisp_named(world, kind, "SPECIAL") ||
            !lisp_list_length(world, clause, &count)) {
            return false;
        }
        while (lisp_take(world, &clause, &name)) {
            if (!lisp_bindable(world, name)) {
                return false;
            }
            lisp_store(world, names, lisp_cons(world, name, *names));
            if (world->error != NULL) {
                return false;
            }
        }
    }
    return true;
}

bool lisp_special_declarations(LispWorld *world, LispValue *body, LispValue *declared)
{
    LispValue remaining = *body;
    LispValue form, kind;
    while (lisp_take(world, &remaining, &form) && lisp_take(world, &form, &kind) &&
           lisp_named(world, kind, "DECLARE")) {
        if (!collect_specials(world, form, declared)) {
            lisp_error(world, "program-error: malformed SPECIAL declaration");
            return false;
        }
        lisp_store(world, body, remaining);
    }
    return true;
}

bool lisp_declared_special(LispWorld *world, LispValue declarations, LispValue name)
{
    LispValue declared;
    while (lisp_take(world, &declarations, &declared)) {
        if (declared == name) {
            return true;
        }
    }
    return false;
}

bool lisp_bind_in_scope(LispWorld *world, LispValue name, LispValue value,
                        LispValue declarations, LispValue *environment)
{
    if (declarations != LISP_NIL && lisp_declared_special(world, declarations, name) &&
        !lisp_proclaimed_special(world, name)) {
        return lisp_bind_dynamic(world, name, value) &&
               lisp_mark_special_reference(world, name, environment);
    }
    return lisp_bind(world, name, value, environment);
}

bool lisp_mark_special_references(LispWorld *world, LispValue declarations, LispValue *environment)
{
    LispValue name;
    while (lisp_take(world, &declarations, &name)) {
        if (!lisp_proclaimed_special(world, name) &&
            !lisp_mark_special_reference(world, name, environment)) {
            return false;
        }
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
