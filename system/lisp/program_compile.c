/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "program.h"

#include <stdlib.h>

enum ProgramRoot { PROGRAM_ENTRY, PROGRAM_FORM, PROGRAM_MACROS, PROGRAM_ROOTS };

static void stage_macro(LispWorld *world, LispValue operands, LispValue *undo)
{
    LispValue name, args = operands;
    if (!lisp_take(world, &args, &name) || !lisp_bindable(world, name)) {
        lisp_error(world, "program-error: expected a macro name");
        return;
    }
    if (!lisp_reserve(world, 3, 0)) {
        return;
    }
    const LispValue *symbol = lisp_object(world, name, LISP_SYMBOL);
    LispValue bindings = lisp_cons(world, symbol[LISP_SYM_FUNCTION], symbol[LISP_SYM_MACRO]);
    LispValue saved = lisp_cons(world, name, bindings);
    lisp_store(world, undo, lisp_cons(world, saved, *undo));
    if (world->error == NULL) {
        bool previous = world->loading_seed;
        world->loading_seed = true;
        lisp_define(world, operands, LISP_NIL, true);
        world->loading_seed = previous;
    }
}

static void stage_declaration(LispWorld *world, LispValue form, LispValue *undo)
{
    LispValue operator, name;
    if (!lisp_take(world, &form, &operator)) {
        return;
    }
    if (lisp_named(world, operator, "DEFMACRO")) {
        stage_macro(world, form, undo);
    } else if ((lisp_named(world, operator, "DEFVAR") ||
                lisp_named(world, operator, "DEFPARAMETER")) &&
               lisp_take(world, &form, &name) && lisp_bindable(world, name)) {
        lisp_proclaim_special(world, name, LISP_UNBOUND, false);
    }
}

static void restore_macros(LispWorld *world, LispValue undo)
{
    LispValue saved;
    while (lisp_take(world, &undo, &saved)) {
        const LispValue *entry = lisp_pair(world, saved);
        const LispValue *bindings = lisp_pair(world, entry[1]);
        LispValue *symbol = lisp_object(world, entry[0], LISP_SYMBOL);
        lisp_store(world, &symbol[LISP_SYM_FUNCTION], bindings[0]);
        lisp_store(world, &symbol[LISP_SYM_MACRO], bindings[1]);
    }
}

static bool read_program(LispWorld *world, const char *source, LispValue *roots, LispSourceRun *run)
{
    if (!lisp_read(world, "(defun " LISP_PROGRAM_ENTRY " ())", &roots[PROGRAM_ENTRY])) {
        return false;
    }
    LispValue *name = lisp_pair(world, lisp_pair(world, roots[PROGRAM_ENTRY])[1]);
    LispValue *tail = lisp_pair(world, name[1]) + 1;
    while (lisp_read_next(world, &source, &roots[PROGRAM_FORM])) {
        LispValue form = roots[PROGRAM_FORM];
        stage_declaration(world, form, &roots[PROGRAM_MACROS]);
        if (world->error != NULL) {
            return false;
        }
        lisp_store(world, tail, lisp_cons(world, form, LISP_NIL));
        if (world->error != NULL) {
            return false;
        }
        tail = lisp_pair(world, *tail) + 1;
        run->forms++;
    }
    return world->error == NULL;
}

bool lisp_program_compile(LispWorld *world, const char *path, LispSourceRun *run,
                          ModuleBuffer *module)
{
    run->stage = "file";
    char *source = lisp_read_source_bytes(world, path, &run->version);
    if (source == NULL) {
        return false;
    }
    uint32_t mark = lisp_root_mark(world);
    LispValue roots[PROGRAM_ROOTS] = {LISP_NIL, LISP_NIL, LISP_NIL};
    run->stage = "read";
    bool ok =
        lisp_root_push(world, roots, PROGRAM_ROOTS) && read_program(world, source, roots, run);
    if (ok) {
        run->stage = "compile";
        lisp_store(world, &roots[PROGRAM_FORM], lisp_cons(world, roots[PROGRAM_ENTRY], LISP_NIL));
        ok = world->error == NULL && lisp_compile_forms(world, roots[PROGRAM_FORM], module);
    }
    restore_macros(world, roots[PROGRAM_MACROS]);
    lisp_root_restore(world, mark);
    free(source);
    return ok;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
