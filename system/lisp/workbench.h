/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_LISP_WORKBENCH_H
#define CONS32_LISP_WORKBENCH_H

#include "repl_start.h"

#define LISP_PATH_BYTES 256u
#define LISP_PREVIEW_BYTES 512u

typedef struct LispPreview {
    char text[LISP_PREVIEW_BYTES];
    uint32_t length;
    bool truncated;
} LispPreview;

void lisp_workbench_start(LispWorld *);
bool lisp_workbench_command(LispWorld *, const char *);
void lisp_preview_value(LispWorld *, LispValue, bool readable, LispPreview *);
void lisp_preview_console(const LispPreview *);
bool lisp_workbench_path(const char *, char *absolute);
int lisp_run_program(LispWorld *, int32_t argc, char **argv, LispLaunchMode);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
