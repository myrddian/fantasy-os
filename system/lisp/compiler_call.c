/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "module.h"

static LispValue compiler_call(LispWorld *world, LispValue forms)
{
    LispValue compiler = lisp_intern(world, "%CC-COMPILE", 11);
    LispValue quote = lisp_intern(world, "QUOTE", 5);
    if (world->error != NULL || !lisp_reserve(world, 4, 0)) {
        return LISP_NIL;
    }
    LispValue values = lisp_cons(world, forms, LISP_NIL);
    LispValue argument = lisp_cons(world, quote, values);
    LispValue arguments = lisp_cons(world, argument, LISP_NIL);
    LispValue call = lisp_cons(world, compiler, arguments);
    return lisp_eval(world, call, LISP_NIL, 0);
}

bool lisp_compile_forms(LispWorld *world, LispValue forms, ModuleBuffer *out)
{
    LispValue emission = compiler_call(world, forms);
    if (world->error != NULL) {
        return false;
    }
    if (!module_encode(world, emission, out)) {
        lisp_error(world, "program-error: bad or oversized native compiler output");
        return false;
    }
    return true;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
