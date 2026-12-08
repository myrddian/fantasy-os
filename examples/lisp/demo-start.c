/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "demo-start.h"
#include "condition.h"

bool lisp_demo_libraries(LispWorld *world)
{
    if (!lisp_load_compiled(world, "/LISP/PRE.B2") ||
        !lisp_load_compiled(world, "/LISP/COND.B2")) {
        return false;
    }
    lisp_condition_start(world);
    return true;
}

bool lisp_demo_call(LispWorld *world, const char *text)
{
    LispValue form, name;
    if (!lisp_read(world, text, &form)) {
        return false;
    }
    LispValue call = form;
    if (!lisp_take(world, &call, &name) ||
        lisp_native_descriptor(world, lisp_function(world, name)) == NULL) {
        lisp_error(world, "program-error: expected a compiled demo entry");
        return false;
    }
    lisp_eval(world, form, LISP_NIL, 0);
    return world->error == NULL;
}

bool lisp_demo_load(LispWorld *world, const char *module)
{
    return lisp_load_compiled(world, module) && lisp_demo_call(world, "(%demo-init)");
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
