/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_REPL_START_H
#define CONS32_LISP_REPL_START_H

#include "lisp.h"

typedef enum LispLaunchMode { LISP_REPL, LISP_SCRIPT, LISP_BATCH } LispLaunchMode;

typedef struct LispReplOptions {
    int32_t first;
    uint32_t pages;
    bool debugger;
    LispLaunchMode mode;
} LispReplOptions;

bool lisp_repl_options(int32_t, char **, LispReplOptions *);
bool lisp_repl_source_world(LispWorld *, int32_t count, char **sources, bool announce);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
