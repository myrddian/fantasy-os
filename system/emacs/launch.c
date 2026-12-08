/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "condition.h"
#include "module.h"

#include <cons32.h>
#include <kernel.h>
#include <string.h>

static LispWorld world;

static bool call(const char *source)
{
    LispValue form;
    if (!lisp_read(&world, source, &form)) {
        return false;
    }
    lisp_eval(&world, form, LISP_NIL, 0);
    return world.error == NULL;
}

int main(void)
{
    int32_t argc;
    const char variable[] = "*EM-INITIAL-FILE*";
    char **argv = TaskArgv(&argc);
    if (argc > 2) {
        cons32_puts("usage: emacs [FILE]\n");
        return 1;
    }
    if (!lisp_init(&world)) {
        cons32_puts("EMACS: cannot allocate Lisp arenas\n");
        return 1;
    }
    lisp_condition_start(&world);
    if (lisp_load_compiled(&world, "/LISP/COMP.B2") &&
        lisp_load_compiled(&world, "/LISP/COND.B2") && lisp_load_compiled(&world, "/LISP/PRE.B2") &&
        lisp_load_compiled(&world, "/LISP/EMACS.C32M") && call("(%demo-init)")) {
        LispValue symbol = lisp_intern(&world, variable, sizeof(variable) - 1u);
        LispValue path = argc == 2 ? lisp_string(&world, argv[1], strlen(argv[1])) : LISP_NIL;
        if (world.error == NULL) {
            lisp_proclaim_special(&world, symbol, path, true);
            if (call("(emacs *em-initial-file*)")) {
                return 0;
            }
        }
    }
    Print("EMACS: %s\n", world.error == NULL ? "cannot start editor" : world.error);
    return 1;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
