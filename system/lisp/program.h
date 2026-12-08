/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_PROGRAM_H
#define CONS32_LISP_PROGRAM_H

#include "module.h"
#include "source.h"

#define LISP_PROGRAM_ENTRY "%PROGRAM-ENTRY"

typedef struct LispProgramCache {
    char path[24];
    uint32_t stamps[4];
    bool enabled;
} LispProgramCache;

bool lisp_program_compile(LispWorld *, const char *, LispSourceRun *, ModuleBuffer *);
bool lisp_program_eval(LispWorld *, const char *source, const char *absolute, LispSourceRun *);
void lisp_program_cache_init(LispProgramCache *, const char *absolute, uint32_t source_version);
bool lisp_program_cache_load(LispWorld *, const LispProgramCache *);
void lisp_program_cache_save(LispProgramCache *, uint32_t source_version, const ModuleBuffer *);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
