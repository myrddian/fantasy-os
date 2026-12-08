/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "program.h"

#include <kernel.h>
#include <stdlib.h>

static bool install_program(LispWorld *world, const char *path, const char *absolute,
                            LispSourceRun *run)
{
    KFileStat source;
    run->stage = "file";
    if (FileStat(path, &source) != 0 || source.is_dir != 0) {
        lisp_error(world, "file-error: expected a Lisp program source file");
        return false;
    }
    run->version = source.stamp;
    LispProgramCache cache;
    lisp_program_cache_init(&cache, absolute, source.stamp);
    if (lisp_program_cache_load(world, &cache)) {
        return true;
    }
    ModuleBuffer module = {0};
    bool ok = lisp_program_compile(world, path, run, &module) &&
              lisp_module_install(world, &module) != NULL;
    if (ok) {
        lisp_program_cache_save(&cache, run->version, &module);
    }
    free(module.bytes);
    return ok;
}

bool lisp_program_eval(LispWorld *world, const char *source, const char *absolute,
                       LispSourceRun *run)
{
    if (!install_program(world, source, absolute, run)) {
        return false;
    }
    run->stage = "eval";
    LispValue form;
    if (!lisp_read(world, "(" LISP_PROGRAM_ENTRY ")", &form)) {
        return false;
    }
    const LispValue *name = lisp_object(world, lisp_pair(world, form)[0], LISP_SYMBOL);
    if (lisp_native_descriptor(world, name[LISP_SYM_FUNCTION]) == NULL) {
        lisp_error(world, "program-error: expected a native program entry");
        return false;
    }
    lisp_eval(world, form, LISP_NIL, 0);
    return world->error == NULL;
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
