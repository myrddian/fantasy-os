/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_SOURCE_H
#define CONS32_LISP_SOURCE_H

#include "lisp.h"

struct LispSourceLocation {
    const char *path;
    uint32_t version, line, column;
    LispValue form;
};

typedef struct LispSourceRun {
    LispValue result;
    uint32_t version, forms, line, column;
    const char *stage;
} LispSourceRun;

/* Pair callbacks identify occurrences, including separate uses of the same symbol.
 * The fault points into the caller's buffer at the innermost failed read. */
typedef struct LispReadTrace {
    void (*pair)(void *, LispValue, const char *);
    void *data;
    const char *fault;
} LispReadTrace;

typedef const char *(*LispPositionLookup)(void *, LispValue);
const char *lisp_compiler_fault_position(LispWorld *, const LispProcess *, LispPositionLookup, void *);

bool lisp_read_traced(LispWorld *, const char **, LispValue *, const char **start, LispReadTrace *);
bool lisp_read_located(LispWorld *, const char **, LispValue *, const char **start);
char *lisp_read_source_bytes(LispWorld *, const char *, uint32_t *version);
bool lisp_source_run(LispWorld *, const char *, bool seed, LispSourceRun *);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
