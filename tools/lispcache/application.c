/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

static LispValue reverse_onto(LispWorld *world, LispValue items, LispValue other)
{
    while (items != LISP_NIL) {
        LispValue *pair = lisp_pair(world, items);
        LispValue next = pair[1];
        lisp_store(world, &pair[1], other);
        other = items;
        items = next;
    }
    return other;
}

static void declare_special(LispWorld *world, LispValue operator, LispValue operands)
{
    LispValue name;
    if ((lisp_named(world, operator, "DEFVAR") || lisp_named(world, operator, "DEFPARAMETER")) &&
        lisp_take(world, &operands, &name) && lisp_bindable(world, name)) {
        lisp_proclaim_special(world, name, LISP_UNBOUND, false);
    }
}

bool lisp_host_wrap_application(LispWorld *world, LispValue *forms)
{
    uint32_t mark = lisp_root_mark(world);
    LispValue roots[] = {LISP_NIL, LISP_NIL, LISP_NIL};
    if (!lisp_root_push(world, roots, 3)) {
        return false;
    }
    LispValue list = *forms, form;
    while (world->error == NULL && lisp_take(world, &list, &form)) {
        LispValue operator, operands = form;
        bool has_operator = lisp_take(world, &operands, &operator);
        bool definition = has_operator &&
                          (lisp_named(world, operator, "DEFUN") ||
                           lisp_named(world, operator, "DEFMACRO"));
        if (!definition && has_operator) {
            declare_special(world, operator, operands);
        }
        LispValue *target = &roots[definition ? 0 : 1];
        lisp_store(world, target, lisp_cons(world, form, *target));
    }
    bool ok = world->error == NULL && lisp_read(world, "(defun %demo-init ())", &roots[2]);
    if (ok) {
        LispValue *parameters = lisp_pair(world, lisp_pair(world, roots[2])[1]);
        parameters = lisp_pair(world, parameters[1]);
        lisp_store(world, &parameters[1], reverse_onto(world, roots[1], LISP_NIL));
        lisp_store(world, &roots[0], reverse_onto(world, roots[0], LISP_NIL));
        lisp_store(world, forms, lisp_cons(world, roots[2], roots[0]));
        ok = world->error == NULL;
    }
    lisp_root_restore(world, mark);
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
